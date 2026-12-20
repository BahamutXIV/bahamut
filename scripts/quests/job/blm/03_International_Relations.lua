-----------------------------------
-- Quest: International Relations
-- Quest ID: 111263
-- Quest Actor: Blm0j3
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.blackMage.INTERNATIONAL_RELATIONS)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.FLARE } },
}

return quest
