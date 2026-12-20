-----------------------------------
-- Quest: The Chorus of Cataclysm
-- Quest ID: 111246
-- Quest Actor: Whm0j6
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.whiteMage.THE_CHORUS_OF_CATACLYSM)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.BENEDICTION } },
}

return quest
