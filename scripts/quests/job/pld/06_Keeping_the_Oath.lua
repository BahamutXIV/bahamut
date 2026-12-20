-----------------------------------
-- Quest: Keeping the Oath
-- Quest ID: 111286
-- Quest Actor: Pld0j6
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.paladin.KEEPING_THE_OATH)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.HALLOWED_GROUND } },
}

return quest
