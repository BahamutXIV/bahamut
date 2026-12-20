-----------------------------------
-- Quest: Honor Lost
-- Quest ID: 111282
-- Quest Actor: Pld0j2
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.paladin.HONOR_LOST)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.DIVINE_VEIL } },
}

return quest
