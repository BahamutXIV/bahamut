require('quests/etc/etc3g0')

local Etc3g0Quest = bahamut.quest._byQuestId[120003]

function onEventStarted(player, npc)
    if player:hasQuest(120003) == true then
        ownedQuest = player:getQuest(120003)

        if (ownedQuest:getQuestFlag(Etc3g0Quest.FLAG_TALKED_KHUMA_MOSHROCA)) == false then
            ownedQuest:setQuestFlag(Etc3g0Quest.FLAG_TALKED_KHUMA_MOSHROCA, true)
            ownedQuest:saveData()
            npc:setQuestGraphic(player, 0x0)
            Etc3g0Quest.checkNextPhase(player)
        end
    end

    player:endEvent()
end
