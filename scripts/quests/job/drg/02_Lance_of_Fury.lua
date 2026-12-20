-----------------------------------
-- Quest: Lance of Fury
-- Quest ID: 111322
-- Quest Actor: Drg0j2
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.dragoon.LANCE_OF_FURY)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.DISEMBOWEL } },
}

return quest
