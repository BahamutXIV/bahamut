-- A content tick records the Prog move itself, cause 'immediate', because a
-- content hook runs with no event open.

local contentObject = {}

function contentObject.onUpdate(player, area, director)
    local quest = player:getQuest(110015)
    if quest == nil then
        return
    end

    quest:transition(
        {
            milestone = 'probe:briefed',
            prog = { from = 25, to = 30 },
            journal = { phase = 30 },
            cause = 'immediate',
        })
end

return contentObject
