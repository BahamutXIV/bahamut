-----------------------------------
-- Quest: Hearing Voices
-- Quest ID: 111261
-- Quest Actor: Blm0j1
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.blackMage.HEARING_VOICES)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.CONVERT } },
}

return quest
