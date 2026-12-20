-----------------------------------
-- Quest: Requiem for the Fallen
-- Quest ID: 111306
-- Quest Actor: Brd0j6
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.bard.REQUIEM_FOR_THE_FALLEN)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.BATTLE_VOICE } },
}

return quest
