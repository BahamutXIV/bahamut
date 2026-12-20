-----------------------------------
-- Quest: The Voidgate Breathes Gloomy
-- Quest ID: 111264
-- Quest Actor: Blm0j4
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.blackMage.THE_VOIDGATE_BREATHES_GLOOMY)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.SLEEPGA } },
}

return quest
