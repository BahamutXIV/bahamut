-----------------------------------
-- Quest: Proof is in the Pudding
-- Quest ID: 111205
-- Quest Actor: War0j5
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.warrior.PROOF_IS_IN_THE_PUDDING)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.STEEL_CYCLONE } },
}

return quest
