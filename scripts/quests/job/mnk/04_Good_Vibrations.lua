-----------------------------------
-- Quest: Good Vibrations
-- Quest ID: 111224
-- Quest Actor: Mnk0j4
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.monk.GOOD_VIBRATIONS)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.DRAGON_KICK } },
}

return quest
