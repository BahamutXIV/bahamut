function init(thisDirector)
    return '/Director/Guildleve/PrivateGLBattleSweepNormal',
        0x4e25,
        thisDirector.guildleveId,
        6,
        0,
        0,
        0
end

function main(thisDirector)
    local members = thisDirector:getPlayerMembers()
    local active = members[1]:getGuildleveDirector()
    _G.GUILDLEVE_INTEGRATION_LOOKUP_MATCHED =
        active ~= nil and active.actorId == thisDirector.actorId and 1 or 0

    active:startGuildleve()
    active:syncAllInfo()
    active:updateAimNumNow(2, 7)
    -- The start fills the page count of this leve, which completion needs.
    active:updateAimNumNow(3, 2)
    active:updateMarkers(2, 1.5, 2.25, -3.5)
    active:endGuildleve(true)
end
