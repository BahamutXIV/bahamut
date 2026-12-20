-----------------------------------
-- Quest: The Archer's Anthem
-- Quest ID: 111302
-- Quest Actor: Brd0j2
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.bard.THE_ARCHERS_ANTHEM)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.MINUET_OF_RIGOR } },
}

return quest
