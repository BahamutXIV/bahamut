-----------------------------------
-- Quest: Always Bet on Black
-- Quest ID: 111266
-- Quest Actor: Blm0j6
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.blackMage.ALWAYS_BET_ON_BLACK)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.BURST } },
}

return quest
