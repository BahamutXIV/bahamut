-----------------------------------
-- Quest: Power Struggles
-- Quest ID: 111283
-- Quest Actor: Pld0j3
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.paladin.POWER_STRUGGLES)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.HOLY_SUCCOR } },
}

return quest
