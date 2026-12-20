-----------------------------------
-- Quest: Eye of the Dragon
-- Quest ID: 111321
-- Quest Actor: Drg0j1
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.dragoon.EYE_OF_THE_DRAGON)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.JUMP } },
}

return quest
