-----------------------------------
-- Quest: A Song of Bards and Bowmen
-- Quest ID: 111301
-- Quest Actor: Brd0j1
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.bard.A_SONG_OF_BARDS_AND_BOWMEN)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.BALLAD_OF_MAGI } },
}

return quest
