-- Exercise numeric writes, nil clears, and appearance publication.
function onLogin(player)
    player:graphicChange(13, 899, 1, 0, 0)
    player:graphicChange(12, nil)
    player:graphicChange(1, math.huge)
    player:graphicChange(2, -math.huge)
    player:graphicChange(3, 0 / 0)
    player:graphicChange(4, 4294967296)
    player:sendAppearance()
end
